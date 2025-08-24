#include <linux/modules.h>
#include <linux/kernel.h>
#include <linux/cdev.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/minmax.h>

#include <buffer.h>

#define CDEV_NAME "fifo_analog"

//struct for fifo analog cdev
static struct fifo_cdev {
	struct cdev cdev;


	struct mutex lock;

	char* buf;
	size_t head;
	size_t tail;
	const size_t size = 4;	

	wait_queue_head_t read_queue;	
	wait_queue_head_t write_queue;

};

static atomic_t already_open = ATOMIC_INIT(0);

static DECLARE_WAIT_QUEUE_HEAD(waitq);


static int fifo_open(struct inode* inode, struct file* file) {
	if ((file->f_flags & O_NONBLOCK) && atomic_read(&already_open)) { //обработка откр с неблок флагом
		return -EAGAIN;
	}

	try_module_get(THIS_MODULE); //защита от случайного удаления модуля, пока он используется

	while (atomic_cmpxchg(&already_open, 0, 1)) {
		int is_sig;

		if (wait_event_interruptible(waitq, !atomic_read(&already_open))) {
			return -ERESTARTSYS;
		}
		
		//проверям, неблокируемый ли сигнал, если да, завершаем проц
		/*for (int i = 0; i < _NSIG_WORDS && !is_sig; i++) {
			is_sig = current->pending.signal.sig[i] & ~current->blocked.sig[i];
		}
			
		if (is_sig) {
			module_put(THIS_MODULE); //пропускаем fifo_close, поэтому нужно уменьшить счетчик использований
			return -EINTR;
		}*/ 
		//устревший способ проверки на неблокирующий сигнал(из методички), заменил на проверку возв знач wait_ev_interrupt 		
	}
	
	return 0;
}

static int fifo_close(struct inode* inode, struct file* file) {
	atomic_set(&already_open, 0);
	wake_up(&waitq);
	module_put(THIS_MODULE);
	return 0;
}

static int fifo_read(struct file* file, char __user *buf, size_t count, loff_t *offset) {
	struct fifo_cdev *dev = file->private_data; 
	int bytes_read = 0;
	int err = 0;

	while (FIFO_BUF_IS_EMPTY(dev)) { //????
		if (wait_event_interruptible(dev->read_queue, !FIFO_BUF_IS_EMPTY(dev))) {
			return -ERESTARTSYS;
		}
	}

	if (mutex_lock_interruptible(&dev->lock)) {
		return -ERESTARTSYS;
	}	
	
	while (bytes_read < count) {
		size_t chunk = min(count, dev->tail - dev->head);

		if (copy_to_user(buf + bytes_read, dev->buf + buf->head, chunk)) {
			err = -EFAULT;
			break;
		}

		dev->head += chunk;
		bytes_read += chunk;
	}



	if (bytes_read > 0) {
		wake_up_interruptible(&dev->write_queue);
	}

	mutex_unlock(&dev->lock);

	if (err) return err;

	return byted_read;
}

static int fifo_write(struct file* file, char __user *buf, size_t count, loff_t *offset) {
	struct fifo_cdev *dev = file->private_data;
	int bytes_write = 0, err;

	while (FIFO_BUF_IS_FULL(dev)) {
		if (wait_event_interruptible(dev->write_queue, !FIFO_BUF_IS_FULL(dev))) {
			return -ERESTARTSYS;
		}
	}

	if (mutex_lock_interruptible(&dev->lock)) {
                return -ERESTARTSYS;
        }

	while (bytes_write < count) {
		int chunk = min(tail - head, count);
		if (copy_from_user(dev->buf + tail + bytes_write, buf, chunk)) {
			err = -EFAULT;
                        break;
		}
		bytes_write += chunk;
		dev->tail += chunk;
	}

	mutex_unlock(&dev->lock);
	
	if (err) return err;

	return bytes_write;

}

struct file_operations fops = {
	.owner = THIS_MODULE,
	.open = fifo_open,
	.close = fifo_close,
	.read = fifo_read,
	.write = fifo_write
};

int __init fifo_init() {
	fifo_cdev dev = kmalloc(sizeof(fifo_cdev));
	alloc_cahrdev_reigon(&dev->devno, 0, 1, CDEV_NAME);
		
	init_waitqueue_head(&dev->read_queue);
	init_waitqueue_head(&dev->write_queue);

	return 0;
}

