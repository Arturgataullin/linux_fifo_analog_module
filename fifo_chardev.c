#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/cdev.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/minmax.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/ioctl.h>
#include <linux/slab.h>
#include <linux/version.h>

#define DEVICE_COUNT 1
#define CDEV_NAME "fifo_analog"
#define CLASS_NAME "fifo_class"
#define DEVICE_NAME "fifo_analog"
#define BUF_SIZE 10

#define FIFO_BUF_IS_EMPTY(dev) ((dev)->tail == (dev)->head) 
#define FIFO_BUF_IS_FULL(dev) (((dev)->tail + 1) % BUF_SIZE == (dev)->head) //для кольцевого буфера

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 0, 0)
#define OLD_CLASS_INIT
#endif

//struct for fifo analog cdev
struct fifo_cdev {
	struct mutex lock;
	char* buf;
	size_t head;
	size_t tail;
	size_t size;	
	atomic_t already_use;
	wait_queue_head_t read_queue;	
	wait_queue_head_t write_queue;
};

void clear_fifo(struct fifo_cdev* fifo) {
        if (!fifo) return;
        kfree(fifo->buf);
	mutex_destroy(&fifo->lock);
        kfree(fifo);
}

struct fifo_cdev* alloc_fifo(void) {
        struct fifo_cdev* fifo = kzalloc(sizeof(struct fifo_cdev), GFP_KERNEL);
        if (!fifo) return NULL;

        char* buf = kzalloc(sizeof(char) * BUF_SIZE, GFP_KERNEL);
        if (!buf) {
                kfree(fifo);
                return NULL;
        }

        init_waitqueue_head(&fifo->read_queue);
        init_waitqueue_head(&fifo->write_queue);
        fifo->buf = buf;
        fifo->size = BUF_SIZE;
	fifo->head = 0;
    	fifo->tail = 0;
	atomic_set(&fifo->already_use, 0);
	mutex_init(&fifo->lock);
        return fifo;
}
/*
static atomic_t already_open = ATOMIC_INIT(0);
static atomic_t already_use = ATOMIC_INIT(0);
*/
static DECLARE_WAIT_QUEUE_HEAD(waitq);
static struct fifo_cdev* fifo_cdev;

static int fifo_open(struct inode* inode, struct file* file) {
/*
	if ((file->f_flags & O_NONBLOCK) && atomic_read(&already_open)) { //обработка откр с неблок флагом
		return -EAGAIN;
	}
*/
	try_module_get(THIS_MODULE); //защита от случайного удаления модуля, пока он используется
/*
	while (atomic_cmpxchg(&already_open, 0, 1)) {
		//проверяю, неблокируемый ли сигнал, если да, завершаю проц
		if (wait_event_interruptible(waitq, !atomic_read(&already_open))) {
			module_put(THIS_MODULE);
			return -ERESTARTSYS;
		}	
	}	
*/
	pr_info("fifo analog opened\n");
	return 0;
}

static int fifo_close(struct inode* inode, struct file* file) {
/*
	atomic_set(&already_open, 0);
	wake_up(&waitq);
*/
	module_put(THIS_MODULE);
	pr_info("fifo analog closed\n");
	return 0;
}

static ssize_t fifo_read(struct file* file, char __user *buf, size_t count, loff_t *offset) {
	struct fifo_cdev *dev = fifo_cdev; 
	ssize_t bytes_read = 0;
       	int err = 0;

	if (mutex_lock_interruptible(&dev->lock)) {
                return -ERESTARTSYS;
        }

	while (atomic_cmpxchg(&dev->already_use, 0, 1)) {
                mutex_unlock(&dev->lock);

                //проверяю, неблокируемый ли сигнал, если да, завершаю проц
                if (wait_event_interruptible(waitq, !atomic_read(&dev->already_use))) {
                        return -ERESTARTSYS;
                }

                if (mutex_lock_interruptible(&dev->lock)) {
                        return -ERESTARTSYS;
                }

        }

	if (FIFO_BUF_IS_EMPTY(dev)) {
                atomic_set(&dev->already_use, 0);
                wake_up_interruptible(&waitq);
        }
	
	while (FIFO_BUF_IS_EMPTY(dev)) {
		mutex_unlock(&dev->lock);

		if (wait_event_interruptible(dev->read_queue, !FIFO_BUF_IS_EMPTY(dev))) {
			return -ERESTARTSYS;
		}

		if (mutex_lock_interruptible(&dev->lock)) {
                	return -ERESTARTSYS;
        	}	
	}

        atomic_set(&dev->already_use, 1);
	
	while (bytes_read < count && !FIFO_BUF_IS_EMPTY(dev)) {
		size_t chunk, available;

		if (dev->head < dev->tail) {
			available = dev->tail - dev->head;
		}
		else {
			available = dev->size - dev->head;
		}

		chunk = min(count - bytes_read, available);

		if (copy_to_user(buf + bytes_read, dev->buf + dev->head, chunk)) {
			err = -EFAULT;
			break;
		}

		dev->head = (dev->head + chunk) % dev->size;
		bytes_read += chunk;
	}
	
	atomic_set(&dev->already_use, 0);
	if (bytes_read > 0) {
		wake_up_interruptible(&dev->write_queue);
	}

	mutex_unlock(&dev->lock);

	if (err) return err;

	pr_info("fifo read ok\n");
	return bytes_read;
}

static ssize_t fifo_write(struct file* file, const char __user *buf, size_t count, loff_t *offset) {
	struct fifo_cdev *dev = fifo_cdev;
	ssize_t bytes_write = 0;
	int err = 0;
	

	if (mutex_lock_interruptible(&dev->lock)) {
                return -ERESTARTSYS;
        }

	while (atomic_cmpxchg(&dev->already_use, 0, 1)) {
                mutex_unlock(&dev->lock);
                //проверяю, неблокируемый ли сигнал, если да, завершаю проц
                if (wait_event_interruptible(waitq, !atomic_read(&dev->already_use))) {
                        return -ERESTARTSYS;
                }

                if (mutex_lock_interruptible(&dev->lock)) {
                        return -ERESTARTSYS;
                }

        }

	if (FIFO_BUF_IS_FULL(dev)) {
		atomic_set(&dev->already_use, 0);
		wake_up_interruptible(&waitq);
	}

	while (FIFO_BUF_IS_FULL(dev)) {
		mutex_unlock(&dev->lock);

		if (wait_event_interruptible(dev->write_queue, !FIFO_BUF_IS_FULL(dev))) {
			return -ERESTARTSYS;
		}

		if (mutex_lock_interruptible(&dev->lock)) {
        	        return -ERESTARTSYS;
	        }
	}

	atomic_set(&dev->already_use, 1);

	while (bytes_write < count && !FIFO_BUF_IS_FULL(dev)) {
		size_t chunk, available;

		if (dev->tail >= dev->head) {
			available = dev->size - dev->tail;
			if (dev->head == 0) {
				available--;
			}
		}
		else {
			available = dev->head - dev->tail - 1;
		}

		chunk = min(count - bytes_write, available);

		if (copy_from_user(dev->buf + dev->tail, buf + bytes_write, chunk)) {
			err = -EFAULT;
                        break;
		}

		bytes_write += chunk;
		dev->tail = (dev->tail + chunk) % dev->size;
	}

	atomic_set(&dev->already_use, 0);
	if (bytes_write > 0) {
                wake_up_interruptible(&dev->read_queue);
        }


	mutex_unlock(&dev->lock);
	
	if (err) return err;

	pr_info("fifo write ok\n");
	return bytes_write;

}

struct file_operations fops = {
	.owner = THIS_MODULE,
	.open = fifo_open,
	.release = fifo_close,
	.read = fifo_read,
	.write = fifo_write,
};

static dev_t dev_nums; //major minor pair struct
static struct class *fifo_class; //благодаря ему автоматически создается файл устр в /dev
static struct device* fifo_device; //каждое устройства в linux представлено таким объектом
static struct cdev cdev; //главный файл символьного устр., связываю major номер и fops

static int __init fifo_init(void) {
	int error;
	int alloc_res = alloc_chrdev_region(&dev_nums, 0, DEVICE_COUNT, CDEV_NAME); //регитсрую major и minor номеры в ядре
	if (alloc_res < 0) {
		pr_err("failed to allocate device number\n");
		error = alloc_res;
		goto unregister;
	}
	
	#ifdef OLD_CLASS_INIT
		fifo_class = class_create(THIS_MODULE, CLASS_NAME);
	#else 
		fifo_class = class_create(CLASS_NAME);
	#endif
	if (IS_ERR(fifo_class)) { //IS_ERR макросс для проверки создания классов модулей
		pr_err("failed to create device class\n");
		error = PTR_ERR(fifo_class);
		goto unregister;
	}

	cdev_init(&cdev, &fops);
	int add_res = cdev_add(&cdev, dev_nums, DEVICE_COUNT);
	if (add_res < 0) {
		pr_err("failed to create class\n");
		error = add_res;
		goto class_clear;
	}

	fifo_device = device_create(fifo_class, NULL, dev_nums, NULL, DEVICE_NAME);
	if (IS_ERR(fifo_device)) {
		pr_err("failed to create device\n");
		error = PTR_ERR(fifo_device);
		goto cdev_clear;
	}

	fifo_cdev = alloc_fifo();
	if (!fifo_cdev) {
		pr_err("failed to create fifo\n");
                error = -ENOMEM;
                goto cdev_clear;
	}

	pr_info("fifo module loaded\n");
	return 0;

cdev_clear:
	cdev_del(&cdev);
class_clear:
	class_destroy(fifo_class);
unregister:
	unregister_chrdev_region(dev_nums, DEVICE_COUNT);
	return error;
}


void __exit fifo_exit(void) {
	if (fifo_cdev) {
		if (fifo_cdev) {
        		clear_fifo(fifo_cdev);
	    	}
		if (fifo_device) {
		        device_destroy(fifo_class, dev_nums);
    		}
    		cdev_del(&cdev);
    		if (fifo_class) {
        		class_destroy(fifo_class);
    		}
    		unregister_chrdev_region(dev_nums, DEVICE_COUNT);
    		pr_info("fifo module unloaded\n");
	}
	pr_info("fifo module unloaded\n");
}

module_init(fifo_init);
module_exit(fifo_exit);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Arthur05Gataullin");
MODULE_DESCRIPTION("fifo analog chardev driver");
